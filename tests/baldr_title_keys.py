"""Keyboard decide on a hovered BALDR SKY title button wait (numeric only).

Boots the shipped game to its title button wait in fresh temporary save
dirs, then per trial: pointer-clicks a visible button (control), or hovers
the same kind of button with the pointer and taps Space / Return. Expected
(BALDR SKY Dive1 manager Update 0x5fe980): the keyboard decide activates
the hovered button exactly like the pointer click (callback 2); with no
button hovered, or on a button the pointer click also leaves inert, the
keys change nothing. Prints only labels, counts and 0/1 outcomes.
"""
import ctypes as ct
import json
import os
import sys
import tempfile
from pathlib import Path


def main():
    game = Path(sys.argv[1]).resolve()
    repo = Path(__file__).resolve().parents[1]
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
        build = repo / build
    lib = ct.CDLL(str(build / "libnexas_core.dylib"))
    lib.nexas_game_create.argtypes = []
    lib.nexas_game_create.restype = ct.c_void_p
    lib.nexas_game_call.argtypes = [ct.c_void_p, ct.c_char_p]
    lib.nexas_game_call.restype = ct.c_char_p
    lib.nexas_game_open.argtypes = [ct.c_void_p, ct.c_char_p, ct.c_char_p, ct.c_char_p]
    lib.nexas_game_open.restype = ct.c_int32
    lib.nexas_game_destroy.argtypes = [ct.c_void_p]
    lib.nexas_game_destroy.restype = None
    lib.nexas_game_key.argtypes = [ct.c_void_p, ct.c_char_p, ct.c_int32]
    lib.nexas_game_key.restype = None
    lib.nexas_game_step.argtypes = [ct.c_void_p, ct.c_int32]
    lib.nexas_game_step.restype = ct.c_int32
    lib.nexas_game_pointer.argtypes = [ct.c_void_p, ct.c_int32, ct.c_float, ct.c_float, ct.c_int32]
    lib.nexas_game_pointer.restype = None

    def sig(frame):
        return (
            tuple(sorted(frame.get("Buttons") or [])),
            frame.get("HistoryCount"),
            bool(frame.get("Ended")),
            frame.get("MessageSerial"),
            frame.get("BackgroundRow"),
        )

    def trial(actions):
        """actions: ('click'|'hover_key'|'key', point_index_or_None, key_name)."""
        with tempfile.TemporaryDirectory() as saves:
            h = ct.c_void_p(lib.nexas_game_create())
            try:
                def gcall(op, **kw):
                    raw = lib.nexas_game_call(h, json.dumps(dict(Op=op, **kw)).encode())
                    return json.loads(raw) if raw else {}

                def gframe():
                    return gcall("Frame", Skipping=False, BgmPlaying=True)

                def step(n=1):
                    for _ in range(n):
                        lib.nexas_game_step(h, 16)

                def tap(name):
                    lib.nexas_game_key(h, name.encode(), 1)
                    step(3)
                    lib.nexas_game_key(h, name.encode(), 0)
                    step(3)

                rc = lib.nexas_game_open(h, str(game).encode(), saves.encode(),
                                         str(Path(saves) / "settings.json").encode())
                if int(rc) != 0:
                    return -1, []
                frame, stable, reached = {}, 0, False
                for i in range(6000):
                    step(2)
                    if i % 10 == 0:
                        frame = gframe()
                    if frame.get("Buttons"):
                        stable += 1
                        if stable >= 15:
                            reached = True
                            step(60)
                            frame = gframe()
                            break
                        continue
                    stable = 0
                    if i % 20 == 0:
                        tap("Return")
                    if frame.get("Ended"):
                        break
                if not reached:
                    return -2, []
                sig0 = sig(frame)
                btns = set(frame.get("Buttons") or [])
                points = []
                for im in frame.get("Images") or []:
                    if im.get("Id") in btns:
                        layer = im.get("Layer") or {}
                        if (layer.get("Opacity") or 0) > 0:
                            points.append((float(layer.get("X") or 0), float(layer.get("Y") or 0)))
                mode, index, key_name = actions
                if mode in ("click", "hover_key"):
                    if index is None or index >= len(points):
                        return -3, points
                    x, y = points[index]
                    lib.nexas_game_pointer(h, 0, ct.c_float(x), ct.c_float(y), 0)
                    step(30 if mode == "hover_key" else 3)
                    if mode == "hover_key":
                        tap(key_name)
                    else:
                        lib.nexas_game_pointer(h, 1, ct.c_float(x), ct.c_float(y), 0)
                        step(3)
                        lib.nexas_game_pointer(h, 2, ct.c_float(x), ct.c_float(y), 0)
                        step(3)
                else:
                    tap(key_name)
                for _ in range(200):
                    step(2)
                    if sig(gframe()) != sig0:
                        return 1, points
                return 0, points
            finally:
                lib.nexas_game_destroy(h)

    # The support checker writes diagnostics to fd 2; keep library output private.
    saved_stderr = os.dup(2)
    results = []
    try:
        devnull = os.open(os.devnull, os.O_WRONLY)
        os.dup2(devnull, 2)
        try:
            first_points = trial(("key", None, "Space"))[1]
            activating = inert = None
            for idx in range(len(first_points)):
                got, _ = trial(("click", idx, None))
                if got == 1 and activating is None:
                    activating = idx
                elif got == 0 and inert is None:
                    inert = idx
                if activating is not None and inert is not None:
                    break
            checks = []
            if activating is None:
                checks.append(("pointer_control", 0, 1))
            else:
                checks.append(("pointer_control", trial(("click", activating, None))[0], 1))
                checks.append(("hover_space", trial(("hover_key", activating, "Space"))[0], 1))
                checks.append(("hover_return", trial(("hover_key", activating, "Return"))[0], 1))
                if inert is not None:
                    checks.append(("disabled_hover_space", trial(("hover_key", inert, "Space"))[0], 0))
            checks.append(("unhovered_space", trial(("key", None, "Space"))[0], 0))
            checks.append(("unhovered_return", trial(("key", None, "Return"))[0], 0))
            results = [(label, got, exp) for label, got, exp in checks]
            results.append(("buttons", len(first_points), len(first_points)))
        finally:
            os.close(devnull)
    finally:
        os.dup2(saved_stderr, 2)
        os.close(saved_stderr)

    failures = 0
    for label, got, exp in results:
        print(f"{label}={got} expected={exp}")
        if label != "buttons" and got != exp:
            failures += 1
    print(f"failures={failures}")
    if failures:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
