#!/usr/bin/env python3
"""BALDR SKY save-confirmation dialog, hitbox and cancellation regression test.

Drives the real player headlessly in a fresh temporary save/settings directory.
Output is spoiler-free: only aggregate booleans, rect/signature counts and sanitized
failure codes; no dialogue, script/asset names or raw game output are printed.

BALDR layout evidence (Dive1 executable):
- Save-list item click asks CCheckWindow type 0 at 0x615c07..0x615c48 (save bar path
  0x615e75..0x615ebf), from the raw control rows 0x239/0x23a/0x23b.
- CCheckWindow ctor 0x44be00 loads the BALDR dialog SPM at 0x44c30f (string VA
  0x6f01e4) and creates the background and decoration objects at 0x44c415..0x44c7e1.
  The background is frame 0 at (400,300); the checkbox label is frame 9 at
  (716,328); two frame-1 lines sit at (400,300); two frame-2 ornaments at
  x = 400 +- max(text_width/2 + 60, 190) with frame-3 children (type 0 clamps to
  +-190); row 0x239/0x23a labels are frames 7/8 (`row - 0x232`).
- CCheckWindowButton ctor 0x4382a0 loads the same SPM at 0x4384cd (string VA
  0x6ef09c), places base frame 4 and its row label from raw X/Y, and hit-tests the
  frame-4 pixels (0x438130 delegates to child +0x144).
- Neighboring rows: raw 584/585 are the two choices at (280,305)/(420,305); raw
  586 is the check control at (650,340); raw 583 has no frames and raw 587 is an
  unrelated option.
- Prompt text: type 0/1 use exe literals at 0x6effdc/0x6efff0 in Dive1; the
  shipped archives have no matching prompt data, so the player uses short generic
  copy for those two verified actions. Type 0/1 text object creation is
  0x44c47d (12px, packed colour 0xe0f0ff); placement 0x44c8a1 is
  x = 400 - width/2 - left_bearing, y = 300 - height/2 - left_bearing - 30.
  Ornament x is 400 +- max(text_width/2 + 60, 0xbe) at 0x44c631..0x44c64b.
- Selection: update 0x44b690 sets hovered/focused row 0x239/0x23a/0x23b and calls
  0x438770(1/0) on the old/new choice. Settled selected base frame 4 and marker
  frame 5 use whiten flag 0x20 at value 0x100; rest uses normal 0x80 at 0x100.
  Labels settle at y=0 with value 0x100 either way (child +0x168 at y=-40 is the
  slide-in duplicate); the two frame-1 lines are intentional separate copies.
"""
import ctypes as ct
import hashlib
import json
import os
from pathlib import Path
import sys
import tempfile


class DrawItem(ct.Structure):
    _fields_ = [
        ("kind", ct.c_int32), ("texture", ct.c_int32), ("length", ct.c_int32), ("flags", ct.c_int32),
        ("sx", ct.c_float), ("sy", ct.c_float), ("sw", ct.c_float), ("sh", ct.c_float),
        ("x", ct.c_float), ("y", ct.c_float), ("w", ct.c_float), ("h", ct.c_float),
        ("opacity", ct.c_float), ("angle", ct.c_float), ("ox", ct.c_float), ("oy", ct.c_float),
        ("color", ct.c_uint32), ("color2", ct.c_uint32), ("color3", ct.c_uint32),
        ("outline", ct.c_float),
        ("clip_x", ct.c_float), ("clip_y", ct.c_float), ("clip_w", ct.c_float), ("clip_h", ct.c_float),
        ("aux", ct.c_int32), ("aux2", ct.c_int32),
        ("quad", ct.c_float * 8),
    ]


class Lib:
    def __init__(self, build):
        self.lib = ct.CDLL(str(build / "libnexas_core.dylib"))
        l = self.lib
        l.nexas_game_create.restype = ct.c_void_p
        l.nexas_game_destroy.argtypes = [ct.c_void_p]
        l.nexas_game_open.argtypes = [ct.c_void_p, ct.c_char_p, ct.c_char_p, ct.c_char_p]
        l.nexas_game_open.restype = ct.c_int32
        l.nexas_game_step.argtypes = [ct.c_void_p, ct.c_int32]
        l.nexas_game_step.restype = ct.c_int32
        l.nexas_game_pointer.argtypes = [ct.c_void_p, ct.c_int32, ct.c_float, ct.c_float, ct.c_int32]
        l.nexas_game_key.argtypes = [ct.c_void_p, ct.c_char_p, ct.c_int32]
        l.nexas_game_call.argtypes = [ct.c_void_p, ct.c_char_p]
        l.nexas_game_call.restype = ct.c_char_p
        l.nexas_game_draw.argtypes = [
            ct.c_void_p, ct.POINTER(ct.POINTER(DrawItem)), ct.POINTER(ct.c_char_p), ct.POINTER(ct.c_int32)
        ]
        l.nexas_game_draw.restype = ct.c_int32

    def call(self, g, op, **kw):
        raw = self.lib.nexas_game_call(g, json.dumps(dict(Op=op, **kw)).encode("utf-8"))
        if not raw:
            return {}
        try:
            return json.loads(raw.decode("utf-8"))
        except Exception:
            return {}

    def step(self, g, n=1):
        for _ in range(n):
            self.lib.nexas_game_step(g, 16)

    def pointer(self, g, typ, x, y, button=0):
        self.lib.nexas_game_pointer(g, typ, float(x), float(y), int(button))

    def key(self, g, name, down):
        self.lib.nexas_game_key(g, name.encode("utf-8"), 1 if down else 0)

    def draw(self, g):
        items = ct.POINTER(DrawItem)()
        strings = ct.c_char_p()
        ssize = ct.c_int32()
        n = self.lib.nexas_game_draw(g, ct.byref(items), ct.byref(strings), ct.byref(ssize))
        out = []
        if n > 0:
            for i in range(n):
                it = items[i]
                out.append((
                    int(it.kind), float(it.x), float(it.y), float(it.w), float(it.h), float(it.opacity),
                    float(it.sx), float(it.sy), float(it.sw), float(it.sh), int(it.aux),
                ))
        return out

    def frame(self, g, n=1):
        # The real player draws every frame; draw builds screen hit rectangles.
        last = []
        for _ in range(n):
            self.step(g, 1)
            last = self.draw(g)
        return last

    def click(self, g, x, y, button=0):
        self.pointer(g, 0, x, y, button); self.frame(g)
        self.pointer(g, 1, x, y, button); self.frame(g)
        self.pointer(g, 2, x, y, button); self.frame(g, 2)

    def tap(self, g, name, after=2):
        self.key(g, name, True); self.frame(g)
        self.key(g, name, False); self.frame(g, after)


# Exact expected sprite signatures (kind, x, y, w, h, sx, sy, sw, sh) at full opacity.
# Sources are the BALDR dialog SPM frames 0..9; destinations follow the Dive1 ctor
# anchors above (400x300 background, type-0 clamped +-190 ornaments, row X/Y controls).
BG_FRAME0 = (0, 0, 222, 800, 157, 0, 0, 800, 157)
BG_LINE = (0, 1, 298, 799, 4, 0, 158, 799, 4)
BG_ORN_L = (0, 170, 260, 80, 80, 200, 163, 80, 80)
BG_ORN_R = (0, 550, 260, 80, 80, 200, 163, 80, 80)
BG_EDGE_L = (0, 204, 271, 12, 58, 281, 163, 12, 58)
BG_EDGE_R = (0, 584, 271, 12, 58, 281, 163, 12, 58)
CHECK_LABEL = (0, 632, 320, 169, 19, 0, 163, 169, 19)
YES_BASE = (0, 280, 305, 99, 33, 0, 183, 99, 33)
YES_MARK = (0, 280, 318, 99, 7, 0, 251, 99, 7)
YES_LABEL = (0, 280, 305, 99, 33, 0, 217, 99, 33)
NO_BASE = (0, 420, 305, 99, 33, 0, 183, 99, 33)
NO_MARK = (0, 420, 318, 99, 7, 0, 251, 99, 7)
NO_LABEL = (0, 420, 305, 99, 33, 100, 183, 99, 33)
CHECK_ICON_RECT = (0, 643, 333, 15, 15)

YES_CENTER = (330.0, 322.0)
NO_CENTER = (470.0, 322.0)


def sig_count(draw, sig, exact_n=None):
    n = 0
    kind, x, y, w, h, sx, sy, sw, sh = sig
    for it in draw:
        if it[0] != kind or it[5] < 0.99:
            continue
        if (abs(it[1] - x) <= 0.6 and abs(it[2] - y) <= 0.6 and
                abs(it[3] - w) <= 0.6 and abs(it[4] - h) <= 0.6 and
                abs(it[6] - sx) <= 0.6 and abs(it[7] - sy) <= 0.6 and
                abs(it[8] - sw) <= 0.6 and abs(it[9] - sh) <= 0.6):
            n += 1
    return n


def rect_count(draw, rect):
    kind, x, y, w, h = rect
    n = 0
    for it in draw:
        if it[0] != kind or it[5] < 0.99:
            continue
        if (abs(it[1] - x) <= 0.6 and abs(it[2] - y) <= 0.6 and
                abs(it[3] - w) <= 0.6 and abs(it[4] - h) <= 0.6):
            n += 1
    return n


def aux_count(draw, sig, aux):
    kind, x, y, w, h, sx, sy, sw, sh = sig
    n = 0
    for it in draw:
        if it[0] != kind or it[5] < 0.99 or it[10] != aux:
            continue
        if (abs(it[1] - x) <= 0.6 and abs(it[2] - y) <= 0.6 and
                abs(it[3] - w) <= 0.6 and abs(it[4] - h) <= 0.6 and
                abs(it[6] - sx) <= 0.6 and abs(it[7] - sy) <= 0.6 and
                abs(it[8] - sw) <= 0.6 and abs(it[9] - sh) <= 0.6):
            n += 1
    return n


def prompt_items(draw):
    # BALDR prompt text: 12x12 glyph cells, near x=400 and y=264, full opacity.
    out = []
    for it in draw:
        if it[0] != 2 or it[5] < 0.99:
            continue
        if (abs(it[6] - 12.0) <= 0.6 and abs(it[7] - 12.0) <= 0.6 and
                250.0 <= it[1] <= 400.0 and 255.0 <= it[2] <= 280.0):
            out.append(it)
    return out


def selected(draw, yes=True):
    base, mark = (YES_BASE, YES_MARK) if yes else (NO_BASE, NO_MARK)
    return aux_count(draw, base, 0x20) == 1 and aux_count(draw, mark, 0x20) == 1


def unselected(draw, yes=True):
    base, mark = (YES_BASE, YES_MARK) if yes else (NO_BASE, NO_MARK)
    return aux_count(draw, base, 0x0) == 1 and aux_count(draw, mark, 0x0) == 1


def has_any_confirm_frame(draw):
    # Detect a confirmation independently of the expected fixed BALDR layout:
    # legacy wrong-frame Yes (169x19 around y 283) or fixed 99x33 controls/frame0.
    for it in draw:
        if it[0] != 0 or it[5] < 0.99:
            continue
        w, h, y = it[3], it[4], it[2]
        if abs(w - 169) <= 0.6 and abs(h - 19) <= 0.6 and 260 <= y <= 350:
            return True
        if abs(w - 99) <= 0.6 and abs(h - 33) <= 0.6 and 300 <= y <= 340:
            return True
        if abs(w - 800) <= 0.6 and abs(h - 157) <= 0.6 and 218 <= y <= 226:
            return True
    return False


def snapshot_slot(save_dir, slot=1):
    path = save_dir / ("save%02d.json" % slot)
    digest = hashlib.sha256(path.read_bytes()).hexdigest() if path.exists() else None
    return digest


def state_hash(lib, g):
    cap = lib.call(g, "Capture", AtChoice=False)
    raw = (json.dumps(cap.get("Scene", {}), sort_keys=True) + "|" + str(cap.get("Summary", "")) +
           "|" + json.dumps(cap.get("Choices", []), sort_keys=True))
    return hashlib.sha256(raw.encode("utf-8")).hexdigest()[:16]


def reach_saveable(lib, g, max_ms=30000, click_xy=(400.0, 235.0)):
    next_click = 0
    next_check = 0
    for ms in range(0, max_ms, 16):
        lib.step(g, 1)
        if ms >= next_click:
            next_click = ms + 500
            for typ in (0, 1, 2):
                lib.pointer(g, typ, *click_xy, 0)
        if ms >= next_check:
            next_check = ms + 250
            st = lib.call(g, "State")
            if st.get("CanSave"):
                cap = lib.call(g, "Capture", AtChoice=False)
                hist = lib.call(g, "History")
                scene = cap.get("Scene", {}) if isinstance(cap, dict) else {}
                if scene.get("WindowVisible") and cap.get("Summary") and isinstance(hist, list) and hist:
                    return ms
    return -1


def main():
    if len(sys.argv) < 2:
        print("usage: baldr_save_confirm.py <game folder> [--build <core build folder>]")
        return 2
    game = Path(sys.argv[1]).resolve()
    build_arg = "build/core"
    rest = sys.argv[2:]
    i = 0
    while i < len(rest):
        if rest[i] == "--build" and i + 1 < len(rest):
            build_arg = rest[i + 1]
            i += 2
        elif rest[i].startswith("--build="):
            build_arg = rest[i].split("=", 1)[1]
            i += 1
        else:
            i += 1
    build = Path(build_arg)
    if not build.is_absolute():
        build = Path(__file__).resolve().parents[1] / build
    if not (build / "libnexas_core.dylib").exists():
        print(json.dumps({"ok": False, "failures": ["missing_library"]}, sort_keys=True))
        return 2

    lib = Lib(build)
    failures = []
    out = {
        "ok": False,
        "failures": failures,
        "dialog_background": False,
        "dialog_decor": False,
        "yes_control_frames": False,
        "no_control_frames": False,
        "check_control_icon": False,
        "neighboring_rows": False,
        "no_click_cancels": False,
        "right_click_cancels": False,
        "escape_cancels": False,
        "slot_unchanged_on_cancel": False,
        "load_after_cancel": False,
        "overwrite_changes_slot": False,
        "load_after_overwrite": False,
        "loaded_state": {},
        "initial_occupied": False,
        "confirm_open_via_ui": False,
        "prompt_text": False,
        "prompt_placement": False,
        "load_prompt_text": False,
        "rest_selection_clear": False,
        "hover_selection": False,
        "keyboard_selection": False,
    }

    with tempfile.TemporaryDirectory(prefix="baldr_save_confirm_") as tmp:
        save_dir = Path(tmp) / "game"
        save_dir.mkdir(parents=True, exist_ok=True)
        settings_path = save_dir / "settings.json"
        g = ct.c_void_p(lib.lib.nexas_game_create())
        try:
            rc = lib.lib.nexas_game_open(
                g, str(game).encode("utf-8"), str(save_dir).encode("utf-8"), str(settings_path).encode("utf-8")
            )
            if rc != 0:
                failures.append("open")
                return finish(out)

            ready_ms = reach_saveable(lib, g)
            out["ready_ms"] = ready_ms
            if ready_ms < 0:
                failures.append("ready")
                return finish(out)

            # Runtime neighboring-row data check (no names printed).
            rows = {r: lib.call(g, "Button", Row=r) for r in (583, 584, 585, 586, 587)}
            out["neighboring_rows"] = (
                rows[583].get("On", -1) < 0 and rows[583].get("Off", -1) < 0 and
                rows[584].get("X") == 280 and rows[584].get("Y") == 305 and
                rows[585].get("X") == 420 and rows[585].get("Y") == 305 and
                rows[586].get("X") == 650 and rows[586].get("Y") == 340 and
                rows[586].get("Extra", -1) >= 0 and rows[587].get("X") == 320
            )
            if not out["neighboring_rows"]:
                failures.append("neighboring_rows")

            state_a = state_hash(lib, g)
            if not (lib.call(g, "SaveSlot", Slot=1) or {}).get("Ok"):
                failures.append("save_initial")
                return finish(out)
            slot_file = save_dir / "save01.json"
            slot_sha_a = snapshot_slot(save_dir)
            info_a = lib.call(g, "SaveInfo", Slot=1)
            out["initial_occupied"] = bool(slot_sha_a and info_a)
            if not out["initial_occupied"]:
                failures.append("initial_occupied")

            # --- Open the real save list with F5 and click occupied slot 1 ---
            lib.tap(g, "F5", after=2)
            lib.frame(g, 60)
            lib.click(g, 300.0, 60.0, 0)
            confirm_draw = lib.frame(g, 45)
            out["confirm_open_via_ui"] = has_any_confirm_frame(confirm_draw)
            if not out["confirm_open_via_ui"]:
                failures.append("confirm_open_via_ui")

            # Exact BALDR dialog background and controls.
            bg = sig_count(confirm_draw, BG_FRAME0)
            lines = sig_count(confirm_draw, BG_LINE)
            decor = (
                sig_count(confirm_draw, BG_ORN_L) >= 1 and sig_count(confirm_draw, BG_ORN_R) >= 1 and
                sig_count(confirm_draw, BG_EDGE_L) >= 1 and sig_count(confirm_draw, BG_EDGE_R) >= 1 and
                lines >= 2 and sig_count(confirm_draw, CHECK_LABEL) >= 1
            )
            out["dialog_background"] = bg == 1
            out["dialog_decor"] = decor
            yes_ok = (sig_count(confirm_draw, YES_BASE) == 1 and sig_count(confirm_draw, YES_MARK) == 1 and
                      sig_count(confirm_draw, YES_LABEL) == 1)
            no_ok = (sig_count(confirm_draw, NO_BASE) == 1 and sig_count(confirm_draw, NO_MARK) == 1 and
                     sig_count(confirm_draw, NO_LABEL) == 1)
            out["yes_control_frames"] = yes_ok
            out["no_control_frames"] = no_ok
            out["check_control_icon"] = rect_count(confirm_draw, CHECK_ICON_RECT) == 1

            # Prompt text: 12x12 run centered above the controls (y = 300 - 6 - 30).
            prompts = prompt_items(confirm_draw)
            out["prompt_text"] = len(prompts) == 1
            out["prompt_placement"] = (
                len(prompts) == 1 and abs(prompts[0][2] - 264.0) <= 1.0 and
                300.0 <= prompts[0][1] <= 370.0
            )

            # Rest state must not highlight either choice: normal frames (aux 0).
            rest_ok = unselected(confirm_draw, True) and unselected(confirm_draw, False)
            out["rest_selection_clear"] = rest_ok

            for code, good in (
                ("dialog_background", bg == 1), ("dialog_decor", decor),
                ("yes_control_frames", yes_ok), ("no_control_frames", no_ok),
                ("check_control_icon", out["check_control_icon"]),
                ("prompt_text", out["prompt_text"]),
                ("prompt_placement", out["prompt_placement"]),
                ("rest_selection_state", rest_ok),
            ):
                if not good:
                    failures.append(code)

            # Mouse hover highlights only the hovered choice (whiten/focus flag 0x20).
            lib.pointer(g, 0, *YES_CENTER, 0)
            hover_yes = lib.frame(g, 10)
            lib.pointer(g, 0, *NO_CENTER, 0)
            hover_no = lib.frame(g, 10)
            lib.pointer(g, 0, 600.0, 100.0, 0)
            hover_clear = lib.frame(g, 10)
            hover_ok = (
                selected(hover_yes, True) and unselected(hover_yes, False) and
                selected(hover_no, False) and unselected(hover_no, True) and
                unselected(hover_clear, True) and unselected(hover_clear, False)
            )
            out["hover_selection"] = hover_ok
            if not hover_ok:
                failures.append("hover_selection_state")

            # Keyboard selection: with no focused row, either direction first selects
            # row 0x239 (YES), then Left/Right toggles 0x239 <-> 0x23a; Escape cancels.
            lib.tap(g, "Right", after=2)
            key_yes = lib.frame(g, 4)
            lib.tap(g, "Right", after=2)
            key_no = lib.frame(g, 4)
            lib.tap(g, "Left", after=2)
            key_yes2 = lib.frame(g, 4)
            key_ok = (
                selected(key_yes, True) and unselected(key_yes, False) and
                selected(key_no, False) and unselected(key_no, True) and
                selected(key_yes2, True) and unselected(key_yes2, False)
            )
            out["keyboard_selection"] = key_ok
            if not key_ok:
                failures.append("keyboard_selection_state")
            lib.tap(g, "Escape", after=2)
            after_esc = lib.frame(g, 60)
            out["escape_cancels"] = not has_any_confirm_frame(after_esc)
            if not out["escape_cancels"]:
                failures.append("escape_cancels")
            slot_unchanged = (
                snapshot_slot(save_dir) == slot_sha_a and lib.call(g, "SaveInfo", Slot=1) == info_a
            )

            # --- Click No: must cancel without writing ---
            lib.click(g, 300.0, 60.0, 0)
            lib.frame(g, 45)
            lib.click(g, *NO_CENTER, 0)
            after_no = lib.frame(g, 60)
            out["no_click_cancels"] = not has_any_confirm_frame(after_no)
            if not out["no_click_cancels"]:
                failures.append("no_click_cancels")
                # close it so the remaining control checks run on baseline too
                lib.tap(g, "Escape", after=2)
                lib.frame(g, 60)
            slot_unchanged = slot_unchanged and (
                snapshot_slot(save_dir) == slot_sha_a and lib.call(g, "SaveInfo", Slot=1) == info_a
            )

            # --- Right-click cancel control on a fresh occupied-slot prompt ---
            lib.click(g, 300.0, 60.0, 0)
            lib.frame(g, 45)
            lib.click(g, 600.0, 100.0, 1)
            after_rc = lib.frame(g, 60)
            out["right_click_cancels"] = not has_any_confirm_frame(after_rc)
            if not out["right_click_cancels"]:
                failures.append("right_click_cancels")
            slot_unchanged = slot_unchanged and (
                snapshot_slot(save_dir) == slot_sha_a and lib.call(g, "SaveInfo", Slot=1) == info_a
            )
            out["slot_unchanged_on_cancel"] = slot_unchanged
            if not slot_unchanged:
                failures.append("slot_changed_on_cancel")

            # Close the save list with a right click.
            lib.click(g, 600.0, 100.0, 1)
            lib.frame(g, 60)

            # --- Load via real F6 path after cancellation ---
            lib.tap(g, "F6", after=2)
            lib.frame(g, 60)
            lib.click(g, 300.0, 60.0, 0)
            load_confirm_draw = lib.frame(g, 45)
            out["load_prompt_text"] = len(prompt_items(load_confirm_draw)) == 1
            if not out["load_prompt_text"]:
                failures.append("load_prompt_text")
            lib.click(g, *YES_CENTER, 0)
            load_draw = lib.frame(g, 60)
            load_closed = not has_any_confirm_frame(load_draw)
            out["load_after_cancel"] = (
                load_closed and bool(lib.call(g, "State").get("CanSave")) and state_hash(lib, g) == state_a
            )
            out["loaded_state"]["after_cancel"] = out["load_after_cancel"]
            if not out["load_after_cancel"]:
                failures.append("load_after_cancel")
            if not load_closed:
                # Clean up only so the remaining baseline checks can run.
                lib.tap(g, "Escape", after=2)
                lib.frame(g, 60)
                lib.click(g, 600.0, 100.0, 1)
                lib.frame(g, 60)

            # --- Advance to a distinct state and overwrite slot 1 using Yes ---
            state_b = state_a
            for _ in range(8):
                lib.click(g, 400.0, 300.0, 0)
                lib.frame(g, 20)
                if lib.call(g, "State").get("CanSave") and state_hash(lib, g) != state_a:
                    state_b = state_hash(lib, g)
                    break
            if state_b == state_a:
                failures.append("advance_state")
                return finish(out)

            lib.tap(g, "F5", after=2)
            lib.frame(g, 60)
            lib.click(g, 300.0, 60.0, 0)
            lib.frame(g, 45)
            lib.click(g, *YES_CENTER, 0)
            overwrite_draw = lib.frame(g, 60)
            overwrite_closed = not has_any_confirm_frame(overwrite_draw)
            out["overwrite_changes_slot"] = overwrite_closed and (
                snapshot_slot(save_dir) != slot_sha_a and lib.call(g, "SaveInfo", Slot=1) != info_a
            )
            if not out["overwrite_changes_slot"]:
                failures.append("overwrite_changes_slot")

            # Close save list/confirm and load slot 1 via F6; must restore state B, not A.
            if not overwrite_closed:
                lib.tap(g, "Escape", after=2)
                lib.frame(g, 60)
            lib.click(g, 600.0, 100.0, 1)
            lib.frame(g, 60)
            lib.tap(g, "F6", after=2)
            lib.frame(g, 60)
            lib.click(g, 300.0, 60.0, 0)
            lib.frame(g, 45)
            lib.click(g, *YES_CENTER, 0)
            final_draw = lib.frame(g, 60)
            final_closed = not has_any_confirm_frame(final_draw)
            loaded_b = (
                final_closed and bool(lib.call(g, "State").get("CanSave")) and
                state_hash(lib, g) == state_b and state_b != state_a
            )
            out["load_after_overwrite"] = loaded_b
            out["loaded_state"]["after_overwrite"] = loaded_b
            if not loaded_b:
                failures.append("load_after_overwrite")

            out["ok"] = not failures
        except Exception as e:
            failures.append("error_" + type(e).__name__)
            out["ok"] = False
        finally:
            lib.lib.nexas_game_destroy(g)
    return finish(out)


def finish(out):
    print(json.dumps(out, sort_keys=True))
    return 0 if out.get("ok") else 1


if __name__ == "__main__":
    sys.exit(main())
