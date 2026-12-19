#!/usr/bin/env python3
"""BALDR SKY choice-end auto/skip settings regression test.

Drives the real player headlessly with fresh temporary save directories and settings
files. Output is spoiler-free: only aggregate case counts and sanitized case labels.
"""
import ctypes as ct
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


class Lib:
    def __init__(self, build):
        self.lib = ct.CDLL(str(build / "libnexas_core.dylib"))
        l = self.lib
        l.nexas_engine_create.restype = ct.c_void_p
        l.nexas_engine_call.argtypes = [ct.c_void_p, ct.c_char_p]
        l.nexas_engine_call.restype = ct.c_char_p
        l.nexas_engine_destroy.argtypes = [ct.c_void_p]
        l.nexas_game_create.restype = ct.c_void_p
        l.nexas_game_destroy.argtypes = [ct.c_void_p]
        l.nexas_game_open.argtypes = [ct.c_void_p, ct.c_char_p, ct.c_char_p, ct.c_char_p]
        l.nexas_game_open.restype = ct.c_int32
        l.nexas_game_step.argtypes = [ct.c_void_p, ct.c_int32]
        l.nexas_game_step.restype = ct.c_int32
        l.nexas_game_call.argtypes = [ct.c_void_p, ct.c_char_p]
        l.nexas_game_call.restype = ct.c_char_p
        l.nexas_game_pointer.argtypes = [ct.c_void_p, ct.c_int32, ct.c_float, ct.c_float, ct.c_int32]
        l.nexas_game_key.argtypes = [ct.c_void_p, ct.c_char_p, ct.c_int32]
        l.nexas_game_events.argtypes = [ct.c_void_p]
        l.nexas_game_events.restype = ct.c_char_p


def find_choice_entry(build, game, save_dir):
    """Find a scene entry whose first choice is reached with the fewest click waits."""
    rows = subprocess.check_output(
        [str(build / "nexas_tools"), "scenes", str(game)], text=True, stderr=subprocess.DEVNULL
    ).splitlines()
    lib = None
    engine = None
    try:
        lib = ct.CDLL(str(build / "libnexas_core.dylib"))
        lib.nexas_engine_create.restype = ct.c_void_p
        lib.nexas_engine_call.argtypes = [ct.c_void_p, ct.c_char_p]
        lib.nexas_engine_call.restype = ct.c_char_p
        lib.nexas_engine_destroy.argtypes = [ct.c_void_p]
        engine = ct.c_void_p(lib.nexas_engine_create())

        def call(op, **kw):
            raw = lib.nexas_engine_call(engine, json.dumps(dict(Op=op, **kw)).encode())
            return json.loads(raw.decode()) if raw else {}

        if not call("Open", GameDir=str(game), SaveDir=save_dir).get("Ok"):
            return None
        best = None
        for row in rows:
            fields = row.split("\t")
            if len(fields) < 2:
                continue
            file, fn = fields[0], int(fields[1])
            if not call("Start", File=file, Function=fn).get("Ok"):
                continue
            clicks = 0
            for _ in range(4000):
                wait = call("Run")
                kind = wait.get("Kind")
                if kind == 0:
                    clicks += 1
                    call("Resume")
                elif kind == 1:
                    call("Resume")
                elif kind == 2:
                    frame = call("Frame", Skipping=False, BgmPlaying=True)
                    choices = len(frame.get("Choices", []))
                    if choices >= 2 and (best is None or clicks < best[0]):
                        best = (clicks, choices, file, fn)
                    break
                elif kind == 4:
                    frame = call("Frame", Skipping=False, BgmPlaying=True)
                    buttons = frame.get("Buttons", [])
                    call("Resume", Value=buttons[0] if buttons else 0)
                elif kind == 6:
                    call("Resume")
                else:
                    break
        return best
    finally:
        if engine is not None:
            lib.nexas_engine_destroy(engine)


def run_case(lib, game, entry, options, mode, exit_kind, expect_active):
    _clicks, expect_choices, file, fn = entry
    # Every case gets a fresh temporary save/settings directory.
    with tempfile.TemporaryDirectory() as save_dir:
        settings_path = os.path.join(save_dir, "settings.json")
        opts = {}
        if mode == "skip":
            opts["121"] = 0  # all-text skip so the read-only rule cannot mask the choice rule
        opts.update({str(k): int(v) for k, v in options.items()})
        if opts:
            with open(settings_path, "w", encoding="utf-8") as f:
                json.dump({"Options": opts}, f)
        g = ct.c_void_p(lib.lib.nexas_game_create())
        try:
            rc = lib.lib.nexas_game_open(
                g, str(game).encode(), save_dir.encode(), settings_path.encode()
            )
            if rc != 0:
                return False, "open failed", None, None

            def gcall(req):
                raw = lib.lib.nexas_game_call(g, json.dumps(req).encode())
                return json.loads(raw.decode()) if raw else {}

            if not gcall({"Op": "StartScript", "File": file, "Function": fn}).get("Ok"):
                return False, "start failed", None, None

            choices = 0
            # Advance the opening dialogue with clicks that stay below the choice column.
            for fr in range(4000):
                lib.lib.nexas_game_step(g, 16)
                lib.lib.nexas_game_events(g)
                cap = gcall({"Op": "Capture", "AtChoice": False})
                n = len(cap.get("Scene", {}).get("Choices", []))
                if n:
                    choices = n
                    break
                if fr % 4 == 0:
                    lib.lib.nexas_game_pointer(g, 1, 400.0, 300.0, 0)
                    lib.lib.nexas_game_pointer(g, 2, 400.0, 300.0, 0)
            if choices < 2:
                return False, "no choice reached", None, None

            # Let all choice items fade in before touching mode or input.
            for _ in range(120):
                lib.lib.nexas_game_step(g, 16)
                lib.lib.nexas_game_events(g)

            gcall({"Op": "ToggleAuto" if mode == "auto" else "ToggleSkip"})
            before = gcall({"Op": "State"})
            key = "Auto" if mode == "auto" else "Skip"
            other = "Skip" if mode == "auto" else "Auto"
            if not before.get(key) or before.get(other):
                return False, "mode not active before choice exit", before.get(key), None

            if exit_kind == "key":
                lib.lib.nexas_game_key(g, b"Down", 1)
                lib.lib.nexas_game_key(g, b"Down", 0)
                lib.lib.nexas_game_key(g, b"Space", 1)
                lib.lib.nexas_game_key(g, b"Space", 0)
            else:
                y = 180.0 - 25.0 * (choices - 1) + 20.0
                lib.lib.nexas_game_pointer(g, 1, 400.0, y, 0)
                lib.lib.nexas_game_pointer(g, 2, 400.0, y, 0)
            for _ in range(3):
                lib.lib.nexas_game_step(g, 16)
                lib.lib.nexas_game_events(g)

            after = gcall({"Op": "State"})
            cap = gcall({"Op": "Capture", "AtChoice": False})
            left = len(cap.get("Scene", {}).get("Choices", []))
            active = bool(after.get(key))
            other_active = bool(after.get(other))
            ok = active == expect_active and not other_active and left == 0
            detail = "active=%s expected=%s other=%s choices_left=%d" % (
                active, expect_active, other_active, left
            )
            return ok, detail if not ok else "ok", active, before.get(key)
        finally:
            lib.lib.nexas_game_destroy(g)


def main():
    if len(sys.argv) < 2:
        print("usage: baldr_modes.py <game folder> [build folder]", file=sys.stderr)
        return 2
    game = Path(sys.argv[1]).resolve()
    build = (
        Path(sys.argv[2]).resolve()
        if len(sys.argv) > 2
        else Path(__file__).resolve().parents[1] / "build/core"
    )
    # The support checker writes diagnostics to fd 2; keep all library output private.
    saved_stderr = os.dup(2)
    devnull = os.open(os.devnull, os.O_WRONLY)
    os.dup2(devnull, 2)
    try:
        lib = Lib(build)
        with tempfile.TemporaryDirectory() as tmp:
            entry = find_choice_entry(build, game, tmp)
        if not entry:
            print("baldr_modes: no choice entry found")
            return 2
        cases = [
            # label, options, mode, exit path, mode should still be active after the choice
            ("default/auto/key", {}, "auto", "key", True),
            ("default/auto/ptr", {}, "auto", "ptr", True),
            ("default/skip/ptr", {}, "skip", "ptr", True),
            ("default/skip/key", {}, "skip", "key", True),
            ("zero/auto/key", {"712": 0, "715": 0}, "auto", "key", True),
            ("zero/skip/ptr", {"712": 0, "715": 0}, "skip", "ptr", True),
            ("712/auto/key", {"712": 1}, "auto", "key", False),
            ("712/auto/ptr", {"712": 1}, "auto", "ptr", False),
            ("712/skip/ptr", {"712": 1}, "skip", "ptr", True),
            ("715/skip/ptr", {"715": 1}, "skip", "ptr", False),
            ("715/skip/key", {"715": 1}, "skip", "key", False),
            ("715/auto/key", {"715": 1}, "auto", "key", True),
            ("712+715/auto/key", {"712": 1, "715": 1}, "auto", "key", False),
            ("712+715/auto/ptr", {"712": 1, "715": 1}, "auto", "ptr", False),
            ("712+715/skip/key", {"712": 1, "715": 1}, "skip", "key", False),
            ("712+715/skip/ptr", {"712": 1, "715": 1}, "skip", "ptr", False),
            ("713/auto/ptr", {"713": 1}, "auto", "ptr", True),
            ("713/skip/ptr", {"713": 1}, "skip", "ptr", True),
        ]
        failed = 0
        for i, (label, options, mode, exit_kind, expect) in enumerate(cases):
            ok, detail, _, _ = run_case(lib, game, entry, options, mode, exit_kind, expect)
            if not ok:
                failed += 1
                print("FAIL case %d (%s): %s" % (i + 1, label, detail))
        print("baldr_modes: %d cases, %d failed" % (len(cases), failed))
        return 0 if failed == 0 else 1
    except Exception as exc:  # sanitized: never print raw exception text
        print("baldr_modes: internal error (%s)" % type(exc).__name__)
        return 2
    finally:
        os.dup2(saved_stderr, 2)
        os.close(saved_stderr)
        os.close(devnull)


if __name__ == "__main__":
    sys.exit(main())
