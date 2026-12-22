#!/usr/bin/env python3
"""BALDR SKY toggled Skip Mode right-click exit regression test.

Drives the real player headlessly with fresh temporary save/settings directories.
The skip setting is applied through the shipped Config screen (Message tab, row
700) and Skip Mode is entered through the control bar; no settings file is
injected. Output is limited to case labels, booleans and aggregate counts; no
dialogue, names, script/game filenames or raw game output are printed.

Expected exe behavior (Dive1): a right press while toggled Skip Mode is active
clears the mode and does not dispatch SystemMenu or open the system bar.
"""

import ctypes as ct
import json
import os
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from baldr_mode_bar import (  # noqa: E402
    SKIP_BTN_X, Lib, close_game, enable_mode, move, open_game, reach_visible_story,
)


def state(lib, g):
    return lib.state(g)


def history_len(lib, g):
    return lib.history_len(g)


def click(lib, g, x, y, button=0):
    lib.click(g, x, y, button)


def key_event(lib, g, name, down):
    lib.lib.nexas_game_key.argtypes = [ct.c_void_p, ct.c_char_p, ct.c_int32]
    lib.lib.nexas_game_key(g, name.encode("utf-8"), 1 if down else 0)


def open_story(lib, game):
    """Open a fresh temporary session with defaults and reach visible story."""
    tmp = tempfile.TemporaryDirectory(prefix="baldr_skip_exit_")
    g = None
    try:
        save = Path(tmp.name) / "save"
        g, rc = open_game(lib, game, save)
        if rc != 0:
            raise RuntimeError("open")
        marker = {}
        if not reach_visible_story(lib, g, marker):
            raise RuntimeError("story")
        lib.step(g, 1)
        return tmp, g
    except Exception:
        if g is not None:
            close_game(lib, g)
        tmp.cleanup()
        raise


def apply_all_text_via_config(lib, g):
    """Open Config through the control bar and choose the on-screen all-text radio."""
    move(lib, g, 300.0, 300.0, 12)
    move(lib, g, 730.0, 585.0, 12)
    if not state(lib, g).get("ControlBar"):
        return False
    click(lib, g, 730.0, 585.0, 0)
    lib.step(g, 45)
    # Message tab (raw row 109), then all-text radio (raw row 700).
    click(lib, g, 170.0, 550.0, 0)
    lib.step(g, 10)
    click(lib, g, 170.0, 550.0, 0)
    lib.step(g, 40)
    click(lib, g, 330.0, 150.0, 0)
    lib.step(g, 10)
    # Right-click closes the Config screen, as in play.
    click(lib, g, 300.0, 300.0, 1)
    lib.step(g, 45)
    return bool(state(lib, g).get("SkipUnread"))


def right_press(lib, g, x=400.0, y=300.0):
    lib.pointer(g, 0, x, y, 1)
    lib.step(g, 1)
    lib.pointer(g, 1, x, y, 1)
    lib.pointer(g, 2, x, y, 1)
    lib.step(g, 1)


def case_pending_deadline(lib, game):
    tmp, g = open_story(lib, game)
    try:
        cfg = apply_all_text_via_config(lib, g)
        move(lib, g, 300.0, 300.0, 12)
        move(lib, g, SKIP_BTN_X, 585.0, 12)
        bar = bool(state(lib, g).get("ControlBar"))
        # Left press on control-bar Skip arms Skip Mode and a pending skip deadline.
        lib.pointer(g, 1, SKIP_BTN_X, 585.0, 0)
        before = state(lib, g)
        h0 = history_len(lib, g)
        # Right press before any frame step, while the trigger is pending.
        lib.pointer(g, 1, 400.0, 300.0, 1)
        after = state(lib, g)
        # Release both buttons.
        lib.pointer(g, 2, SKIP_BTN_X, 585.0, 0)
        lib.pointer(g, 2, 400.0, 300.0, 1)
        lib.step(g, 60)
        end = state(lib, g)
        h1 = history_len(lib, g)
        return {
            "config_applied": cfg,
            "control_bar": bar,
            "armed": bool(before.get("Skip")) and not bool(before.get("Auto")),
            "skip_cleared_on_press": not bool(after.get("Skip")),
            "no_system_bar": not bool(after.get("SystemBar")),
            "no_advance_at_deadline": h1 == h0,
            "stays_off": not bool(end.get("Skip")) and not bool(end.get("SystemBar")),
        }
    finally:
        close_game(lib, g)
        tmp.cleanup()


def case_running_skip(lib, game):
    tmp, g = open_story(lib, game)
    try:
        cfg = apply_all_text_via_config(lib, g)
        enabled = enable_mode(lib, g, True)
        lib.step(g, 30)
        h0 = history_len(lib, g)
        lib.pointer(g, 1, 400.0, 300.0, 1)  # press
        after = state(lib, g)
        lib.pointer(g, 2, 400.0, 300.0, 1)  # release
        lib.step(g, 60)
        end = state(lib, g)
        h1 = history_len(lib, g)
        return {
            "config_applied": cfg,
            "enabled": enabled and h0 > 0,
            "skip_cleared_on_press": not bool(after.get("Skip")),
            "no_system_bar": not bool(after.get("SystemBar")),
            "no_advance_after": h1 == h0,
            "stays_off": not bool(end.get("Skip")) and not bool(end.get("SystemBar")),
        }
    finally:
        close_game(lib, g)
        tmp.cleanup()


def case_skip_off_right_click(lib, game):
    tmp, g = open_story(lib, game)
    try:
        h0 = history_len(lib, g)
        before = state(lib, g)
        right_press(lib, g)
        lib.step(g, 1)
        after = state(lib, g)
        return {
            "skip_was_off": not bool(before.get("Skip")),
            "skip_stays_off": not bool(after.get("Skip")),
            "system_bar_opens": bool(after.get("SystemBar")),
            "no_advance": history_len(lib, g) == h0,
        }
    finally:
        close_game(lib, g)
        tmp.cleanup()


def case_left_click_skip(lib, game):
    tmp, g = open_story(lib, game)
    try:
        cfg = apply_all_text_via_config(lib, g)
        enabled = enable_mode(lib, g, True)
        lib.step(g, 2)
        h0 = history_len(lib, g)
        click(lib, g, 400.0, 300.0, 0)
        lib.step(g, 30)
        end = state(lib, g)
        return {
            "config_applied": cfg,
            "enabled": enabled,
            "skip_stays_on": bool(end.get("Skip")),
            "no_system_bar": not bool(end.get("SystemBar")),
            "keeps_advancing": history_len(lib, g) > h0,
        }
    finally:
        close_game(lib, g)
        tmp.cleanup()


def case_auto_right_click(lib, game):
    tmp, g = open_story(lib, game)
    try:
        enabled = enable_mode(lib, g, False)
        right_press(lib, g)
        lib.step(g, 2)
        end = state(lib, g)
        return {
            "enabled": enabled,
            "auto_unchanged": bool(end.get("Auto")),
            "skip_stays_off": not bool(end.get("Skip")),
            "system_bar_unchanged": bool(end.get("SystemBar")),
        }
    finally:
        close_game(lib, g)
        tmp.cleanup()


def case_held_skip_input(lib, game):
    # Baseline held Ctrl (default ReadSkip): right-click keeps the original dispatch
    # (SystemBar opens, held state not consumed); releasing Ctrl exits the held skip.
    tmp, g = open_story(lib, game)
    try:
        cfg = apply_all_text_via_config(lib, g)
        key_event(lib, g, "LeftCtrl", True)
        armed = state(lib, g)
        h0 = history_len(lib, g)
        lib.pointer(g, 1, 400.0, 300.0, 1)
        after = state(lib, g)
        lib.pointer(g, 2, 400.0, 300.0, 1)
        key_event(lib, g, "LeftCtrl", False)
        released = state(lib, g)
        lib.step(g, 60)
        end = state(lib, g)
        return {
            "config_applied": cfg,
            "armed": bool(armed.get("Skip")) and not bool(armed.get("Auto")),
            "baseline_right_dispatch": bool(after.get("Skip")) and bool(after.get("SystemBar")),
            "pending_timer_preserved": history_len(lib, g) > h0,
            "release_exits_held_skip": not bool(released.get("Skip")) and bool(released.get("SystemBar")),
            "stays_released": not bool(end.get("Skip")) and bool(end.get("SystemBar")),
        }
    finally:
        close_game(lib, g)
        tmp.cleanup()


CASES = [
    ("right_press_pending_deadline", case_pending_deadline),
    ("right_click_running_skip", case_running_skip),
    ("skip_off_right_click", case_skip_off_right_click),
    ("left_click_skip", case_left_click_skip),
    ("auto_right_click", case_auto_right_click),
    ("held_skip_input", case_held_skip_input),
]


def main():
    argv = sys.argv[1:]
    build_arg = None
    if "--build" in argv:
        i = argv.index("--build")
        if i + 1 >= len(argv):
            return 2
        build_arg = argv[i + 1]
        del argv[i:i + 2]
    if len(argv) < 1:
        return 2
    game = Path(argv[0]).resolve()
    build = Path(build_arg).resolve() if build_arg else Path(__file__).resolve().parents[1] / "build/core"
    if not (build / "libnexas_core.dylib").exists():
        print(json.dumps({"ok": False, "failed": ["missing_library"]}))
        return 2
    saved_stderr = os.dup(2)
    devnull = os.open(os.devnull, os.O_WRONLY)
    os.dup2(devnull, 2)
    out = {"ok": False, "failed": [], "cases": {}}
    try:
        lib = Lib(build)
        for label, fn in CASES:
            try:
                checks = fn(lib, game)
            except Exception as exc:
                checks = {"error": type(exc).__name__}
            out["cases"][label] = checks
            if not checks or not all(bool(v) for v in checks.values()):
                out["failed"].append(label)
        out["ok"] = not out["failed"]
        return 0 if out["ok"] else 1
    except Exception as exc:
        out["failed"].append("internal_" + type(exc).__name__)
        return 2
    finally:
        os.dup2(saved_stderr, 2)
        os.close(saved_stderr)
        os.close(devnull)
        print(json.dumps(out, sort_keys=True))


if __name__ == "__main__":
    sys.exit(main())
