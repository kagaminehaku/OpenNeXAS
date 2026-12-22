#!/usr/bin/env python3
"""BALDR SKY backlog closing-fade input regression (spoiler-free counts only).

At a click wait, opening the backlog (control-bar button) swallows input.
Closing it (Escape or right-click) starts a short fade-out during which the
entries are still drawn; a centre press, Space, or wheel-up in that window
must not advance, pick, or reopen -- the original exe gates wait/input
processing while the backlog manager is in its opening/closing transitions
(state 3/6: predicate at 0x5b65f0, called from the wait poller at 0x5e9c89
and the main key handler at 0x5eb68c; manager step 0x449c50, close 0x449dd0).
After the fade, one press must advance exactly once. A key/pointer held
through the fade must not leak an advance on release.

Drives the real player headlessly with a fresh temporary save/settings
directory. Output is limited to aggregate counts and failure codes.
"""
import argparse
import ctypes as ct
import json
import sys
import tempfile
from pathlib import Path

from baldr_control_bar import Lib, button_center

GAME_W = 800.0


def main():
    parser = argparse.ArgumentParser(description="BALDR SKY backlog fade input regression")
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
    lib.lib.nexas_game_wheel.argtypes = [ct.c_void_p, ct.c_float]
    lib.lib.nexas_game_wheel.restype = None
    failures = []
    trials = {}
    out = {"ok": False, "failures": failures, "trials": trials}

    def fail(code):
        if code not in failures:
            failures.append(code)

    with tempfile.TemporaryDirectory(prefix="baldr_backlog_fade_") as tmp:
        save_dir = Path(tmp) / "game"
        save_dir.mkdir(parents=True, exist_ok=True)
        g = ct.c_void_p(lib.lib.nexas_game_create())
        try:
            rc = lib.lib.nexas_game_open(
                g, str(game).encode("utf-8"), str(save_dir).encode("utf-8"),
                str(save_dir / "settings.json").encode("utf-8"))
            if rc != 0:
                fail("open")
                print(json.dumps(out, sort_keys=True))
                return 1

            ready = False
            next_click = 0
            next_check = 0
            for ms in range(0, 60000, 16):
                lib.step(g, 1)
                if ms >= next_click:
                    next_click = ms + 500
                    for typ in (0, 1, 2):
                        lib.pointer(g, typ, 400.0, 235.0, 0)
                if ms >= next_check:
                    next_check = ms + 250
                    if lib.state(g).get("CanSave") and lib.history_len(g) > 0 and lib.capture_state(g):
                        ready = True
                        break
            if not ready:
                fail("ready")
                print(json.dumps(out, sort_keys=True))
                return 1

            def move(x, y):
                lib.pointer(g, 0, x, y, 0)
                lib.step(g, 12)

            def snap():
                return {"hist": lib.history_len(g), "cap": lib.capture_state(g),
                        "draw": len(lib.draw_items(g))}

            def press(x=300.0, y=300.0, button=0):
                lib.pointer(g, 1, x, y, button)
                lib.step(g, 2)
                lib.pointer(g, 2, x, y, button)
                lib.step(g, 2)

            bcx, bcy = button_center(4)  # control-bar backlog button

            move(300.0, 300.0)
            lib.step(g, 40)
            base = snap()
            trials["base_draw"] = base["draw"]

            def is_open(drawn):
                return drawn > base["draw"] + 20

            def open_backlog():
                move(bcx, bcy)
                lib.click(g, bcx, bcy, 0)
                lib.step(g, 20)
                return snap()

            def settle_closed():
                lib.step(g, 90)

            def record(name, before, after):
                trials[name] = {"hist_delta": after["hist"] - before["hist"],
                                "cap_changed": int(after["cap"] != before["cap"]),
                                "draw_vs_base": after["draw"] - base["draw"]}

            def unchanged(name, before, after):
                record(name, before, after)
                if after["hist"] != before["hist"] or after["cap"] != before["cap"]:
                    fail(name)

            # 1. Fully open: centre press and Space are swallowed.
            s = open_backlog()
            if not is_open(s["draw"]):
                fail("open_failed")
            else:
                press()
                unchanged("open_press", s, snap())
                lib.tap(g, "Space")
                lib.step(g, 3)
                unchanged("open_space", s, snap())
                lib.tap(g, "Escape")
                settle_closed()

            # 2. Closing fade (Escape): immediate centre press must not advance.
            s = open_backlog()
            if is_open(s["draw"]):
                lib.key(g, "Escape", True)
                lib.step(g, 1)
                lib.key(g, "Escape", False)
                pre = snap()
                trials["fade_draw_vs_base"] = pre["draw"] - base["draw"]
                press()
                unchanged("fade_press", s, snap())
                settle_closed()
            else:
                fail("reopen_escape_failed")

            # 3. Closing fade (Escape): Space must not advance.
            s = open_backlog()
            if is_open(s["draw"]):
                lib.key(g, "Escape", True)
                lib.step(g, 1)
                lib.key(g, "Escape", False)
                lib.tap(g, "Space")
                lib.step(g, 3)
                unchanged("fade_space", s, snap())
                settle_closed()
            else:
                fail("reopen_space_failed")

            # 4. Closing fade (right-click): immediate centre press must not advance.
            s = open_backlog()
            if is_open(s["draw"]):
                press(button=1)
                lib.step(g, 1)
                pre = snap()
                trials["fade_rightclick_draw_vs_base"] = pre["draw"] - base["draw"]
                press()
                unchanged("fade_press_after_rightclick", s, snap())
                settle_closed()
            else:
                fail("reopen_rightclick_failed")

            # 5. Closing fade: wheel-up must not reopen.
            s = open_backlog()
            if is_open(s["draw"]):
                lib.key(g, "Escape", True)
                lib.step(g, 1)
                lib.key(g, "Escape", False)
                lib.lib.nexas_game_wheel(g, 1.0)
                settle_closed()
                after = snap()
                trials["fade_wheel_draw_vs_base"] = after["draw"] - base["draw"]
                if is_open(after["draw"]):
                    fail("fade_wheel_reopen")
                    lib.tap(g, "Escape")
                    settle_closed()
            else:
                fail("reopen_wheel_failed")

            # 6. Key held from the fade into just after it (< the 61-frame hold-to-skip
            #    threshold): no advance on down, while held, or on release.
            s = open_backlog()
            if is_open(s["draw"]):
                lib.key(g, "Escape", True)
                lib.step(g, 1)
                lib.key(g, "Escape", False)
                lib.key(g, "Space", True)
                lib.step(g, 28)
                lib.key(g, "Space", False)
                lib.step(g, 5)
                unchanged("fade_held_space", s, snap())
                settle_closed()
            else:
                fail("reopen_held_failed")

            # 7. Pointer held likewise: no advance on press, while held, or on release.
            s = open_backlog()
            if is_open(s["draw"]):
                lib.key(g, "Escape", True)
                lib.step(g, 1)
                lib.key(g, "Escape", False)
                lib.pointer(g, 1, 300.0, 300.0, 0)
                lib.step(g, 28)
                lib.pointer(g, 2, 300.0, 300.0, 0)
                lib.step(g, 5)
                unchanged("fade_held_press", s, snap())
                settle_closed()
            else:
                fail("reopen_held_press_failed")

            # 8. OS repeat begun during the fade: a second Space down (no keyup, as the
            #    frontend sends repeats) after the fade must not advance, the release
            #    must not leak, and the next press after release advances once.
            s = open_backlog()
            if is_open(s["draw"]):
                lib.key(g, "Escape", True)
                lib.step(g, 1)
                lib.key(g, "Escape", False)
                lib.key(g, "Space", True)   # during the fade
                lib.step(g, 20)             # fade ends while still held
                lib.key(g, "Space", True)   # OS repeat, no keyup
                lib.step(g, 3)
                unchanged("fade_repeat_space", s, snap())
                lib.key(g, "Space", False)
                lib.step(g, 3)
                unchanged("fade_repeat_space_release", s, snap())
                settle_closed()
                pre = snap()
                lib.tap(g, "Space")  # the key itself, not a click, after release
                lib.step(g, 3)
                post = snap()
                record("after_repeat_release_press", pre, post)
                if post["hist"] - pre["hist"] != 1 or post["cap"] == pre["cap"]:
                    fail("after_repeat_release_press")
                settle_closed()
            else:
                fail("reopen_repeat_failed")

            # 8b. Down-arrow repeat begun during the fade (arrows bypass the repeat
            #     filter): repeat after the fade must not advance; next Down works.
            s = open_backlog()
            if is_open(s["draw"]):
                lib.key(g, "Escape", True)
                lib.step(g, 1)
                lib.key(g, "Escape", False)
                lib.key(g, "Down", True)   # during the fade
                lib.step(g, 20)            # fade ends while still held
                lib.key(g, "Down", True)   # repeat, no keyup
                lib.step(g, 3)
                unchanged("fade_repeat_down", s, snap())
                lib.key(g, "Down", False)
                lib.step(g, 3)
                unchanged("fade_repeat_down_release", s, snap())
                settle_closed()
                pre = snap()
                lib.tap(g, "Down")
                lib.step(g, 3)
                post = snap()
                record("after_repeat_down_release", pre, post)
                if post["hist"] - pre["hist"] != 1 or post["cap"] == pre["cap"]:
                    fail("after_repeat_down_release")
                settle_closed()
            else:
                fail("reopen_repeat_down_failed")

            # 9. After the fade: unrelated input works again (bar shows, press advances once).
            pre = snap()
            move(205.0, 585.0)
            if not lib.state(g).get("ControlBar"):
                fail("bar_after_fade")
            move(300.0, 300.0)
            lib.step(g, 30)
            pre = snap()
            press()
            post = snap()
            record("after_fade_press", pre, post)
            if post["hist"] - pre["hist"] != 1 or post["cap"] == pre["cap"]:
                fail("after_fade_advance")

            out["ok"] = not failures
            print(json.dumps(out, sort_keys=True))
            return 0 if out["ok"] else 1
        finally:
            lib.lib.nexas_game_destroy(g)


if __name__ == "__main__":
    sys.exit(main())
