#!/usr/bin/env python3
"""BALDR SKY Auto-mode cancellation at an ordinary click wait (regression test).

Cancelling Auto Mode at an active ordinary Click wait must not advance the
text at the pending auto deadline. The shipped desktop control used here is
the Shift key in its default player configuration:

    Avalonia Key.LeftShift -> "LeftShift" (MainView OnKeyDown, e.Key.ToString())
    -> NativeGame.Key -> nexas_game_key -> Game::key shift branch
    -> run_input_function(Settings::ShiftRow)
    -> Settings::function(ShiftRow) == InputFunction::Auto (fresh-settings
       default index 1, settings.cpp default_options; the BALDR profile
       branch overrides only RightClick/B, not Shift)
    -> Game::toggle_auto()

A normal down+up is exercised: down toggles Auto off, up must not re-toggle
(the released branch of run_input_function only handles hold-skip).

Expected behaviour, verified against the Dive1 executable with tools/re/ctx.py:
the auto counter [main+0x148] increments per frame only while the mode word
[0x9b7b70] == 0x400 (0x5c00f9; also for wait 0x10 at 0x5c0105), is reset with
the advance flag set at 0x5c0194..0x5c01a0, and the wait only advances when
that flag is set (gate 0x5c0270, step call 0x5c0280 -> 0x5e51f0, wait := 2 at
0x5c0323). Cancelling Auto in the exe is mode := 1 with no wait-state write
(StopAuto: dispatcher slot 0x023 case 0x5f3743 -> 0x5eeb70, store 1 at
0x5eeb7c), so no advance may follow. Ordinary click waits are Steam 0x15c /
Dive1 slot 0x15a (case 0x5f4743 -> 0x6229c0; wait 4 stored at 0x6229c9,
counter reset at 0x6229d3). The in-game mode bar (ctor 0x431f3a, button ctor
0x436ad0, hit 0x436770) is the control case that already cancels correctly.

Scope: ordinary Click waits only (message end == Click). Scripted @a (end
Auto) and @e (end AfterVoice) timers, explicit Time waits, Choice timeouts
and skip timers are intentionally not cancelled by Auto toggle-off and are
not asserted here beyond the controls below.

Audio is pulled 16 ms per simulated step, as the shipped frontend's audio
thread does; without pulling, a voiced line never ends in this harness and
the pending deadline is masked. Drives the real player headlessly with a
fresh temporary save/settings directory per scenario. Output is limited to
aggregate counts, step counts, codes and booleans; no dialogue, names or
raw game output is printed.
"""
import argparse
import ctypes as ct
import json
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import baldr_mode_bar as mb
from baldr_save_tabs import DrawItem


class Lib(mb.Lib):
    """Mode-bar lib plus per-step audio pull and key events (as the frontend sends)."""

    def __init__(self, build):
        super().__init__(build)
        lib = self.lib
        lib.nexas_game_audio_read.argtypes = [ct.c_void_p, ct.POINTER(ct.c_float), ct.c_int32]
        lib.nexas_game_audio_read.restype = ct.c_int32
        lib.nexas_game_key.argtypes = [ct.c_void_p, ct.c_char_p, ct.c_int32]
        lib.nexas_game_key.restype = ct.c_int32
        self._audio_buf = (ct.c_float * 1412)()  # 706 frames = 16 ms at 44100 Hz

    def step(self, g, n=1):
        for _ in range(n):
            self.lib.nexas_game_step(g, 16)
            self.lib.nexas_game_audio_read(g, self._audio_buf, 1412)

    def key(self, g, name, down):
        self.lib.nexas_game_key(g, name.encode("utf-8"), 1 if down else 0)


def draw_textlen(lib, g):
    items = ct.POINTER(DrawItem)()
    strings = ct.c_char_p()
    ssize = ct.c_int32()
    n = lib.lib.nexas_game_draw(g, ct.byref(items), ct.byref(strings), ct.byref(ssize))
    total = 0
    for i in range(max(0, n)):
        if int(items[i].kind) == 2:  # text run
            total += int(items[i].length)
    return total


def capnum(lib, g):
    cap = lib.call(g, "Capture", AtChoice=False)
    if not isinstance(cap, dict):
        return {}
    scene = cap.get("Scene") or {}
    return {"mend": scene.get("MessageEnd"), "choices": len(scene.get("Choices") or [])}


def wait_stable(lib, g, max_steps=900, need=25):
    prev = None
    stable = 0
    for s in range(1, max_steps + 1):
        lib.step(g, 1)
        sig = (lib.history_len(g), draw_textlen(lib, g))
        if sig == prev:
            stable += 1
        else:
            stable = 0
            prev = sig
        if stable >= need:
            return {"steps": s, "hist": sig[0], "textlen": sig[1]}
    return {"steps": max_steps, "hist": prev[0] if prev else -1, "textlen": prev[1] if prev else -1}


def watch_first_change(lib, g, hist0, max_steps):
    for s in range(1, max_steps + 1):
        lib.step(g, 1)
        if lib.history_len(g) != hist0:
            return s
    return -1


def setup_stable_click_line(lib, g, out):
    """Reach a typed ordinary click wait. Returns (hist0, fail_code_or_None)."""
    if not mb.reach_visible_story(lib, g, {}):
        return -1, "setup_not_ready"
    mb.move(lib, g, 300.0, 300.0, 4)
    st1 = wait_stable(lib, g)
    out["stable1"] = st1
    out["cap1"] = capnum(lib, g)
    if out["cap1"].get("mend") != 0 or out["cap1"].get("choices") != 0:
        return -1, "setup_line1_not_ordinary_click"
    lib.click(g, 400.0, 300.0, 0)
    st2 = wait_stable(lib, g)
    out["stable2"] = st2
    out["cap2"] = capnum(lib, g)
    if out["cap2"].get("mend") != 0 or out["cap2"].get("choices") != 0:
        return -1, "setup_line2_not_ordinary_click"
    return st2["hist"], None


def run_scenario(lib, game, name, body):
    out = {"kind": name}
    fail = None
    with tempfile.TemporaryDirectory(prefix=f"baldr_auto_cancel_{name}_") as tmp:
        save_dir = Path(tmp) / "save"
        save_dir.mkdir(parents=True, exist_ok=True)
        g, rc = mb.open_game(lib, game, save_dir)
        out["rc"] = rc
        if rc != 0:
            return out, "open_failed"
        try:
            hist0, fail = setup_stable_click_line(lib, g, out)
            if fail is None:
                fail = body(lib, g, out, hist0)
        finally:
            mb.close_game(lib, g)
    return out, fail


def body_shift_cancel(lib, g, out, hist0):
    if not mb.enable_mode(lib, g, False):  # shipped control-bar mouse click
        return "enable_failed"
    out["auto_after_enable"] = bool(lib.state(g).get("Auto"))
    lib.step(g, 20)
    out["hist_delta_before_cancel"] = lib.history_len(g) - hist0
    if out["hist_delta_before_cancel"] != 0:
        return "advanced_before_cancel"
    lib.key(g, "LeftShift", True)
    lib.step(g, 1)
    out["auto_after_shift_down"] = bool(lib.state(g).get("Auto"))
    if out["auto_after_shift_down"]:
        return "shift_down_did_not_cancel"
    lib.key(g, "LeftShift", False)
    lib.step(g, 2)
    out["auto_after_shift_up"] = bool(lib.state(g).get("Auto"))
    if out["auto_after_shift_up"]:
        return "shift_up_retoggled"
    out["hist_after_cancel_delta"] = lib.history_len(g) - hist0
    out["first_change_step_after_cancel"] = watch_first_change(lib, g, lib.history_len(g), 500)
    if out["first_change_step_after_cancel"] != -1:
        return "shift_cancel_advanced"
    return None


def body_touch_cancel(lib, g, out, hist0):
    # Secondary control: the ToggleAuto operation sent by the touch-bar Auto
    # button on touch builds; same production toggle path as Shift.
    lib.call(g, "ToggleAuto")
    lib.step(g, 1)
    out["auto_after_enable"] = bool(lib.state(g).get("Auto"))
    if not out["auto_after_enable"]:
        return "enable_failed"
    lib.step(g, 20)
    out["hist_delta_before_cancel"] = lib.history_len(g) - hist0
    if out["hist_delta_before_cancel"] != 0:
        return "advanced_before_cancel"
    lib.call(g, "ToggleAuto")
    lib.step(g, 2)
    out["auto_after_cancel"] = bool(lib.state(g).get("Auto"))
    if out["auto_after_cancel"]:
        return "touch_did_not_cancel"
    out["hist_after_cancel_delta"] = lib.history_len(g) - hist0
    out["first_change_step_after_cancel"] = watch_first_change(lib, g, lib.history_len(g), 500)
    if out["first_change_step_after_cancel"] != -1:
        return "touch_cancel_advanced"
    return None


def body_no_cancel(lib, g, out, hist0):
    lib.call(g, "ToggleAuto")
    lib.step(g, 1)
    out["auto_after_enable"] = bool(lib.state(g).get("Auto"))
    if not out["auto_after_enable"]:
        return "enable_failed"
    lib.step(g, 20)
    out["hist_delta_before_watch"] = lib.history_len(g) - hist0
    out["first_change_step_after_enable_plus20"] = watch_first_change(lib, g, hist0, 500)
    if out["first_change_step_after_enable_plus20"] == -1:
        return "no_cancel_did_not_advance"
    return None


def body_modebar_close(lib, g, out, hist0):
    if not mb.enable_mode(lib, g, False):
        return "enable_failed"
    out["auto_after_enable"] = bool(lib.state(g).get("Auto"))
    x = mb.AUTO_X + mb.CLOSE_X + 19.5
    y = mb.BAR_Y + 14.5
    mb.move(lib, g, x, y, 16)
    lib.click(g, x, y, 0)
    lib.step(g, 2)
    out["auto_after_cancel"] = bool(lib.state(g).get("Auto"))
    if out["auto_after_cancel"]:
        return "modebar_close_did_not_cancel"
    out["hist_after_cancel_delta"] = lib.history_len(g) - hist0
    out["first_change_step_after_cancel"] = watch_first_change(lib, g, lib.history_len(g), 500)
    if out["first_change_step_after_cancel"] != -1:
        return "modebar_close_advanced"
    hrec = lib.history_len(g)
    lib.click(g, 400.0, 300.0, 0)
    out["recovery_first_change_step"] = watch_first_change(lib, g, hrec, 80)
    if out["recovery_first_change_step"] == -1:
        return "modebar_recovery_failed"
    return None


def body_manual_click(lib, g, out, hist0):
    lib.call(g, "ToggleAuto")
    lib.step(g, 1)
    out["auto_after_enable"] = bool(lib.state(g).get("Auto"))
    if not out["auto_after_enable"]:
        return "enable_failed"
    lib.step(g, 20)
    out["hist_delta_before_click"] = lib.history_len(g) - hist0
    if out["hist_delta_before_click"] != 0:
        return "advanced_before_click"
    lib.click(g, 400.0, 300.0, 0)
    lib.step(g, 5)
    out["hist_after_click_delta"] = lib.history_len(g) - hist0
    out["auto_after_click"] = bool(lib.state(g).get("Auto"))
    if out["hist_after_click_delta"] != 1:
        return "manual_click_did_not_advance_once"
    if not out["auto_after_click"]:
        return "manual_click_turned_auto_off"
    out["first_change_step_after_click"] = watch_first_change(lib, g, lib.history_len(g), 300)
    # The next advance must come from the new line's own auto cycle, not at
    # the cancelled line's leftover deadline (~170 steps after the click).
    if not (185 < out["first_change_step_after_click"]):
        return "manual_click_next_advance_timing"
    return None


SCENARIOS = [
    ("shift_cancel", body_shift_cancel),
    ("touch_cancel", body_touch_cancel),
    ("no_cancel", body_no_cancel),
    ("modebar_close", body_modebar_close),
    ("manual_click", body_manual_click),
]


def main():
    parser = argparse.ArgumentParser(description="BALDR SKY Auto cancellation at an ordinary click wait")
    parser.add_argument("game", help="game folder")
    parser.add_argument("--build", default="build/core", help="core build folder")
    args = parser.parse_args()

    game = Path(args.game).resolve()
    repo = Path(__file__).resolve().parents[1]
    build = Path(args.build)
    if not build.is_absolute():
        build = repo / build
    if not (build / "libnexas_core.dylib").exists():
        print(json.dumps({"ok": False, "failures": ["missing_library"]}))
        return 2

    lib = Lib(build)
    failures = []
    out = {"ok": False, "failures": failures, "scenarios": {}}
    for name, body in SCENARIOS:
        result, fail = run_scenario(lib, game, name, body)
        out["scenarios"][name] = result
        if fail is not None and fail not in failures:
            failures.append(fail)
    out["ok"] = not failures
    print(json.dumps(out, sort_keys=True))
    return 0 if out["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
