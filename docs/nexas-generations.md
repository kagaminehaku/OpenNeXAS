# NeXAS Engine Generations Reference (2005–2016)

Tài liệu tổng hợp toàn bộ phát hiện từ việc decompile và đối chiếu chéo 5 thế hệ NeXAS (`Parfait.exe`, `Aozora.exe`, `まじこい.exe`, `まじこいＳ.exe`, và gói 5 phần `まじこいＡ－１..５` đời 2016) với mã nguồn `OpenNeXAS`.

Mã nguồn decompile đã được tổ chức đầy đủ (100% độ phủ hàm) tại:
- `ref code/organized_parfait/` — **Parfait ~Chocolat Second Brew~ Re-order** (2005, 1,676 hàm)
- `ref code/organized_aozora/` — **この青空に約束を―** (2006, 1,981 hàm)
- `ref code/organized/` — **真剣で私に恋しなさい！** (2009, 5,941 hàm)

---

## 1. Mối quan hệ kế thừa giữa các thế hệ

Cả 3 bản **kế thừa trực tiếp từ cùng 1 codebase** (đội dev nâng cấp dần theo từng năm, không viết lại từ đầu):
- **Giữ nguyên xuyên suốt (~80% lõi)**:
  - Cây lớp cốt lõi: `CMain`, `CDecode`/`CScript`, `CObject`/`CObjectManager`, `CStand`, `CVisual`, `CMessageWindow`, `CString`, `CChar`, `CBGM`, `CSE`, `CVoice`, `CPack`, `CFile`, `CAnime`, `CMemorySurface`, `CDIBSurface`, `CDSound`, `CDShow`, `CWindow`, `CThread`.
  - Gói lưu trữ `.pac` (`CPack` với nén Huffman / LZSS `CSlide` / Zlib 1.2.1).
  - Bytecode `.bin` dạng lệnh 8 byte (`{uint32 opcode, int32 operand}`), gọi builtin qua `op 0x07` (`(argc << 16) | id`).
  - Vòng đời đối tượng `CObject` (`Update` / `Draw` / `Close` ở đầu vtable) và hệ thống mã văn bản `@`.
- **Thay đổi theo từng đời**:
  1. **Tầng dữ liệu & đồ họa**: nâng cấp dần từ DIBDraw + `Table.pac` (2005) → Direct3D9 + `.ani` + `System.dat` 0x80B (2006) → Direct3D9 + `.spm` + `CActionObject`/`CCounter` + `System.dat` 498 cột (2009).
  2. **Bảng ID builtin kịch bản (`CMain::DispatchScriptBuiltin`)**: đánh số lại theo từng game tùy bộ tính năng (115 → 199 → 405 lệnh).

---

## 2. Bảng đối chiếu điểm vào kỹ thuật 5 thế hệ

| Thành phần | Parfait Re-order (2005) | Aozora (2006) | Majikoi (2009) | Majikoi S (2012, `EXE`) | Majikoi A (2016, `EXE`) |
|---|---|---|---|---|---|
| Tên engine (RTTI) | *(biên dịch `/GR-`, tắt RTTI)* | `CLasys` (124 lớp RTTI) | `CNeXAS` (174 lớp RTTI) | `CNeXAS` (**170 lớp RTTI** với vftable, 129 trùng tên + 5 đổi hoa/thường, 41 lớp mới) | `CNeXAS` (**175 lớp RTTI** mức đỉnh + 9 `collision::*` = 184 lớp có vftable: dùng chung 176 với S, bỏ `CDSound`/`CRandom`, thêm 8 lớp `CLipsynch`, `CGFont`, `CMdi*Window`, `CSS*Window`) |
| Tổng số hàm | 1,676 | 1,981 | 5,941 | 18,340 (`majikois_mem.exe`, 675 khớp BSim ≥ 0.8 với Majikoi) | **6,582** (`A1_mem.exe`; `.text` 2,043,904 B trùng khớp từng byte giữa A-1, A-2, A-4, A-5) |
| Máy ảo `.bin` | `CDecode_VmStep_0040b110` (**25 opcode** `0x00..0x1a`) | `CDecode_VmStep_0043a270` (**41 opcode** `0x00..0x28`) | `CScript_VmStep_0051fa10` (**60 opcode** `0x00..0x3b`) | `FUN_004e5920` (**67 opcode** `0..66`: `61 IntToStr`, `62 ReturnValue`, `63–65 JumpAbs*`, `66 StrToInt` + chuỗi VM, `__GLOBAL.bin` bit-30, hàm người dùng `0x8000..0x8002`) | `FUN_00591270` (**69 opcode** `0..68`, bảng nhảy `0x5920f8`: `0..46` như S, `47` unsigned `>>`, `48..57` `AddVar..ShlVar`, `58` unsigned `>>=`, `59..62` default, `63..68` `IntToStr`..`StrToInt`) |
| Nạp kịch bản `.bin` | `CDecode_LoadBin_0040aca0` | `CDecode_00439e00` | `CScript_LoadBin_0051f6b0` | `CScript::Load` `0x4e67e0` (2 khối `init_codes` + `main_codes`, `str_vars`, hàm người dùng đuôi `0x8000..0x8002`) | `CScript::Load` dùng chung định dạng `Script::parse_majikoi_s` (`492/492` file trong `Script1..5.pac`, `62,487,669` lệnh, ánh xạ `normalize_opcode`) |
| Builtin dispatcher (`op 7`) | `CMain_DispatchScriptBuiltin_0041b980` (**115 lệnh** `0x000..0x072`) | `CMain_DispatchScriptBuiltin_00420853` (**199 lệnh** `0x000..0x0cd`) | `CMain_DispatchScriptBuiltin_0043d620` (**405 lệnh** `0x000..0x194`) | `FUN_00570b70` (**429 nhánh**, **172/172 ID** script gọi đã đối chiếu `EXE` & cài đặt: 86 map thẳng Majikoi + 83 nhánh riêng + 3 user fn) | `FUN_0049cc50` (**451 nhánh** `0x000..0x1c2`, bảng `0x4a7b50`, **181/181 ID** script gọi đã đối chiếu `EXE` & cài đặt, **0 unhandled** trên 1,463 cảnh: gồm `0x13c` spin, `0x145` raster dọc, `0x149` afterimage, `0x17a..0x187` `Sakura.spm`, `0x050/0x051` playlist) |
| Bộ phân phối UI trung tâm | `CMain_DispatchMenuAndUI_004143c0` (187 nhánh) | `CMain_DispatchMenuAndUI_004130f0` (144 nhánh) | `CMain` + `Interface.spm` + `Button.dat` | `Interface.spm` (437 anim) + `Button.dat` (465 dòng) + `ButtonEx.dat` (`CBackLogVoice` + `CBackLog`, `CConfigMenu` `0x4fb930`, `CSaveMenu` `0x540310`, `CExtraMode` `0x538900`) | `Interface.spm` (509 anim; dịch `+12` từ anim 245 do thêm 12 radio cỡ cửa sổ `245..256`) + `Button.dat` (457..477 dòng theo phần) + `ButtonEx.dat` (`CConfigMenu` `0x4cdbf0`, `CSaveMenu` `0x4d4900`, `CExtraMode` `0x50c8d0`, `CBackLogManager` `0x4db0a0`) |
| Parser mã chữ `@` | `CString_ParseTextCodes_00427080` (**16 mã**) | `CString_ParseTextCodes_00430560` (**17 mã**) | `CString_ParseTextCodes_00469d80` (**18 mã**) | Như Majikoi + `@v` chứa `_` (`S050_A1_0001`, 33,122 thẻ) | Như Majikoi S (`@v` chứa `_`, vd `S064_A1_0001`, `Voice1..5.pac` tổng 56,210 `.ogg`) |
| Tầng đồ họa | Chỉ DIBDraw + soft blitter 32bpp (`0x434af0..0x43a1ff`) | Direct3D9 + DIBDraw + `libpng` | Direct3D9 + DIBDraw + `libpng`/`libjpeg` + `.spm` | Thêm `.nmv` (248 file, 7,656 khung, 4 biến thể JPEG/zlib `0x4c1ca0/0x4c2c50/0x4c27e0`) + `.mpg` trong `Effect.pac` (24 clip PS/raw-ES) & `Movie\` (13 clip, gồm >256 MiB `ED11`/`ED12`) | `Effect.pac` chứa toàn bộ **434 `.nmv`** (12,191 khung, 4 biến thể `(0,4)/(3,3)/(3,4)/(4,4)`) và **26 `.mpg`** (800×600, 30 fps, không có thư mục `Movie\`) |
| Bảng dữ liệu | `Table.pac` (`VisualInfo.dat` 148B, `StandInfo.dat` 268B, `BGMInfo.dat` 136B, `EventInfo.dat`) | `System.dat` (ô 0x80B) + bản ghi cố định (`Visual.dat` 84B, `Stand.dat` 140B, `Bgm.dat` 104B, `Event.dat` 396B) | `Config.pac / System.dat` 1 dòng 498 cột + `DatTable` có header cột | `System.dat` **740 cột** (`MAJIKOI_S`, `0x514e80` → `0x83a680..0x83bd08`), 24 `.dat` + 11 `.spm` | 5 gói `まじこいＡ－１..５.pac` trong cùng 1 thư mục (`MAJIKOI_A1..5`), mỗi gói 27 `.dat` gồm `System.dat` **707 cột** + `PackList.dat` (14×2) |
| Gói overlay ưu tiên | `Update` → `Reorder2` → `Reorder` → `Classic` (`0x418820`) | `Update.pac` | `Update.pac` .. `Update5.pac` | `Update8` → … → `Update` (`System.dat` cột 73–88; thực tế có `Update3`/`Update2`) | `PackList.dat` nạp theo thứ tự dòng **first-wins** (`0x48b450`/`0x4719c0`/`0x59bc80`): `Update<n>` → `Update` → `"Config"` (bí danh sang `まじこいＡ－<n>.pac`) → `System` → `Script<n>` → `Voice<n>` → … |
| Con trỏ chuột (`CMouseCursor`) | `Mouse.ani` → `Mouse.bmp` (color-key `#000000`, `0x420650`) | `Mouse.ani` → `Mouse.png` (`0x4250f0`) | `Interface.spm` (col 260/261, `0x41f2f0`) | `Interface.spm` (col 477–480, 4 kiểu A/B/C/D + OS) | `Interface.spm` (col 442–445, anim `268..271`) |
| Boss Key / Panic Mode (`F1`) | `Fake.bmp` (`0x411810`) | `Fake.bmp` | `PanicMode.bmp` (col 7) + tiêu đề col 8 (`無題 - メモ帳`) | `PanicMode.bmp` (col 17) + `無題 - メモ帳` (col 18) | `PanicMode.bmp` (col 21) + `無題 - メモ帳` (col 22) |
| Rule filter chuyển cảnh | `FadeFilterNN.fil` (raw 800×600) | `FadeFilterNN.fil` (raw 800×600, không header) | `RuleNN.fil` (header 8B `w, h` + 800×600) | `RuleNN.fil` (`Rule01..17.fil`, header 8B `w, h` + 800×600) | `RuleNN.fil` (header 8B `w, h` + 800×600, 480,000 B mask) |
| Số khe đứng `CStand` | 14 khe (`0x460d78`), ghép thân + mặt tại `0x425db0` | 33 khe (11 cột × 3 lớp) | Theo `StandPos.dat` | Theo `StandPos.dat` (không có `CDayWindow`) | Theo `StandPos.dat` (`voice_switch_count` col 705 = `59, 67, 69, 61, 63`; exe có thêm chớp mắt `0x4aa980` & nhép môi `CLipsynch` `0x480cd0`, nhưng game không dùng: cột 5, 6 của `Stand.dat` đều là -1) |

---

## 3. Các quy ước đồ họa & mặt nạ alpha đặc thù

### 3.1. Hai định dạng mặt nạ `.fil` của nhân vật đứng (`image_ops.cpp`)
1. **Full-alpha `.fil`** (Aozora & một số asset): mỗi byte `0..255` là độ đục trực tiếp (`0` = trong suốt, `255` = đặc).
2. **Edge-only premultiplied AA `.fil`** (Parfait Re-order, vd `YUI_0101AS.bmp + YUI_0101.fil`):
   - File `.fil` **không có pixel nào giá trị 255** và số pixel khác 0 chiếm dưới 25% ảnh (`!has_255 && non_zero * 4 < pixels`).
   - Pixel trong thân nhân vật có `fil == 0` nhưng màu BMP khác `#000000` là **đục hoàn toàn (alpha = 255)**; pixel viền có `fil > 0` là độ đục khử răng cưa premultiplied; nền đen `#000000` với `fil == 0` là trong suốt (`alpha = 0`).
   - Đã kiểm chứng trên toàn bộ 2,381 file `.fil` của ParfaitRO + Aozora.

### 3.2. Color-key đen `#000000` cho `.ani` dùng `.bmp` không có mask (`engine.cpp`)
- Trong `Parfait.exe` (`CAnime_Sub_0042f230(..., flag=1)` và `CMemorySurface_BlitColorKey32` tại `0x434b50`), mọi sprite `.bmp` 24-bit bên trong file `.ani` không có `-msk.fil` / `-msk.bmp` (như `Mouse.bmp` trong `Mouse.ani`) dùng màu đen `#000000` làm nền trong suốt (`Keyed = true`).

### 3.3. Nhuộm màu stand theo nền (`Visual.dat` / `VisualInfo.dat`)
- Cả Parfait (`0x425db0` lines 264–275) và Aozora đều lưu 3 giá trị RGB môi trường `(r, g, b)` ở đầu mỗi bản ghi nền (`VisualInfo.dat` / `Visual.dat` cols 0..2). Khi stand có effect mode = 0 và nền có `r, g, b >= 0` khác `(255, 255, 255)`, stand tự nhân màu theo RGB nền (chiều tà, ban đêm...).

---

## 4. Mã văn bản inline `@` đầy đủ (3 thế hệ)

Đã hỗ trợ trọn bộ 18 mã trong `MessageText::parse` (`scene.cpp`) và `draw_text` (`text_layout.cpp`):
- `@v<ID>`: phát lồng tiếng (hỗ trợ cả mã chữ cái route).
- `@n`: xuống dòng; `@@`: ký tự `@` nguyên bản.
- `@sWWHH`: đổi kích thước chữ (`WW == 00` chọn nhóm preset 0..4).
- `@wNNNN` / `@tNNNN` / `@p`: tạm dừng khi gõ chữ (`@w` đơn vị 1/100s; `@t` đồng bộ thoại Aozora; `@p` tạm dừng giữa câu).
- `@r<chữ gốc>@<furigana>@`: vẽ ruby/furigana căn giữa ngay phía trên `<chữ gốc>` (`text_layout.cpp`).
- `@h<SUFFIX>` / `@H<SUFFIX>`:
  - Trên **Majikoi**: nạp ảnh chân dung `F_<SUFFIX>.png` trong `Face.pac`.
  - Trên **Aozora (`0x430560`) & Parfait (`0x427080`)**: tự động tìm bản ghi khớp hậu tố sau dấu `_` trong `Stand.dat` / `StandInfo.dat` của nhân vật đang nói để đổi ngay biểu cảm stand trên màn hình + chân dung.
- `@k` / `@a` / `@e`: chế độ kết thúc câu (chạy tiếp không chờ click / tự chuyển / chờ hết voice).
- `@c` / `@l`: căn giữa / căn trái từng dòng.
- `@d`: ẩn văn bản; `@oNNN`: độ dày viền; `@fNN`: thời gian fade; `@mNN`: ghi đè tốc độ chữ 0..32; `@iNN`: nội suy biến số nguyên; `@gNN`: mã gaiji nội tuyến.

---

## 5. Âm thanh & Hệ thống phụ trợ dùng chung

- **Bộ giải mã âm thanh (`audio_mixer.cpp`)**: Ogg Vorbis (`stb_vorbis`), RIFF WAV 8-bit/16-bit PCM (`tag 0x0001`), **MS ADPCM (`tag 0x0002`, khớp `CWaveDecodeADPCM` `0x4fea30`)**, và **IMA/DVI ADPCM (`tag 0x0011`)**.
- **Điều khiển kênh âm thanh**: hỗ trợ đầy đủ 2 kênh nhạc nền (`bgm` + `bgm2` cho Aozora `0x0c2/0x0c4/0x0c6/0x0c8/0x0ca` & Parfait `0x067/0x069/0x06b/0x06d/0x06f`), tạm dừng/tiếp tục (`AudioMixer::set_paused` cho `0x070`/`0x071` Parfait & `0x0cb`/`0x0cc` Aozora), và fade âm lượng kênh SE (`AudioKind::SeVolume` cho `0x064` Parfait & `0x0be` Aozora).
- **Hệ thống màn hình & văn bản đối chiếu exe (2026-12-12)**:
  - **Parfait Re-order (`Parfait.exe`)**: toàn bộ màn hình riêng (`ParfaitTitleScreen`, `ParfaitSelectMap`, `ParfaitDayEffect`, `ParfaitConfigScreen`, `AozoraSaveScreen`/`AozoraBacklogScreen`/`AozoraExtrasScreen` nhánh Parfait, `CheckWindow1..4.bmp`, `CControlBar`/`CAutoModeBar`), hệ thống hiệu ứng `0x01c`/`0x01d` (Staff roll đồng bộ BGM, Cast, Ending10, TitleSnow, YuiPiano + lưu trong save), chế độ nền 9/10/11 (âm bản / blur 5 pass / dusk vignette), âm lượng theo exe (không có hệ số master, SE chia đôi, SystemSE không nhân 3/4), phông 20×30 gap 8, xuống dòng/kinsoku không kéo giãn (`0x427910`), bóng 4 góc chéo (`0x4061a0`), và đầy đủ mã `@t`/`@p`/`@h` (trì hoãn theo đoạn)/`@f`/`@s`/`@i`/`@n`/`@g`/`@o`.
  - **Aozora (`Aozora.exe`)**: toàn bộ màn hình riêng (`AozoraSaveScreen`, `AozoraConfigScreen`, `AozoraBacklogScreen`, `AozoraExtrasScreen` có điều hướng phím/pad, `CHelpChip`/`CEventInfo` `0x061`/`0x062`, các thanh điều khiển), và đối chiếu hoàn chỉnh text/input (`A1_text_message`: `@t`/`@p`/`@h` trì hoãn 200ms, `@oNNN` âm lượng thoại, `@s00HH` 6 nhóm `System.dat`, `@iNN` màu từng ký tự kể cả khi nối câu `@k`, `@fNN` + mặc định 6 frame, `@g`, `@r` nhóm 6 `10×10` nguyên khối, kinsoku có `…` + thụt lề `「`/`『`, viền 8 hướng `[0xa8692c]`, gradient `[0xa86884]`, gạch chân `CMessageLine`, dấu đã đọc `MessageIcon.ani` anim 3, viền đen `CFace`, chuột phải ẩn khung thoại, chuột giữa/`C`/Ctrl/Shift giữ để skip).
- **UI & Hiệu ứng dùng chung cả 3 đời (`game.cpp`)**:
  - `CBGMName` toast tên bài hát góc phải trên có nốt `♪` nảy đúng frame (đọc `Bgm.dat`/`BGMInfo.dat` col 1).
  - `CDayWindow` hiển thị ngày/thứ (`0x01a`/`0x01b`/`0x01c` Majikoi & Aozora; `0x016`/`0x017`/`0x018` Parfait).
  - `CInfoMessage` thanh thông báo (`Game::info()`, nối với Aozora `0x01f`).
  - `PanicMode` phím tắt `F1`: tắt tiếng, đổi tiêu đề cửa sổ sang `無題 - メモ帳`, hiển thị `PanicMode.bmp` (fallback `Fake.bmp`).
  - `CMouseCursor`: tự vẽ con trỏ động từ `Interface.spm` (Majikoi) hoặc `Mouse.ani` (Aozora/Parfait) kèm tự ẩn khi chuột đứng yên 3 giây.
  - Chuyển cảnh & hiệu ứng màn hình: `TransitionFade`, `TransitionCross`, `TransitionRule` (`RuleNN.fil` / `FadeFilterNN.fil`), `TransitionScroll`, `TransitionScrollCross`, `TransitionCurtain`, `TransitionWave`, `TransitionMosaic`, `TransitionTurn`, `ScreenDarken`/`Multiply`/`Add`/`Roll` (`0x0f1`/`0x0f3`/`0x0f4`/`0x109`), `CSpeedLineManager` (`0x107`), `CRadialLineManager` (`0x108`), `CScriptObjectGroup` (`0x090`/`0x091`), `SetSkipJump` (`0x027`).

---

## 6. Ghi chú nhanh cho các game NeXAS mới sau này

Khi gặp một game NeXAS đời 2005–2009 chưa có trong danh sách:
1. Chạy `.\tests\newgame.ps1 -Folder "<thư mục game>"` để xác định thế hệ (kiểu `System.dat` / `Table.pac`), số opcode VM và địa chỉ bảng `DispatchScriptBuiltin`.
2. Toàn bộ phần giải nén `.pac`, giải mã ảnh/`.fil`/`.ani`/`.spm`, âm thanh Ogg/WAV/ADPCM, parser `@` + ruby, hệ thống chuyển cảnh và HUD đã có sẵn và tái sử dụng trực tiếp.
3. Chỉ cần ánh xạ bảng ID builtin của game đó (nếu đánh số khác 3 thế hệ trên) và cấu trúc bảng `.dat` đặc thù (nếu có) trong `profile.cpp` / `engine.cpp` / `script_vm_<đời>.cpp`.
