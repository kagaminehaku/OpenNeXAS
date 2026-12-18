"""Keyboard edge behavior at a VN choice wait (numeric results only).

Finds a script entry whose first choice wait has at least two slots and a
distinct post-pick outcome per slot (engine API, fresh temporary save dir),
then drives the same entry through the game layer with real key taps
(a fresh game and temporary save dir per trial) and checks which slot
index each tap sequence picks. Prints only counts and slot indices;
exits nonzero on any mismatch. Expected (BALDR SKY): Up at the first
shown slot wraps to the last, Down at the last shown slot wraps to the
first; ordinary moves are unchanged.
"""
import ctypes as ct
import hashlib
import json
import subprocess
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
    lib.nexas_engine_create.argtypes = []
    lib.nexas_engine_create.restype = ct.c_void_p
    lib.nexas_engine_call.argtypes = [ct.c_void_p, ct.c_char_p]
    lib.nexas_engine_call.restype = ct.c_char_p
    lib.nexas_engine_destroy.argtypes = [ct.c_void_p]
    lib.nexas_engine_destroy.restype = None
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

    def stable(frame):
        digest = hashlib.sha1(str(frame.get("Program")).encode()).hexdigest()
        values = tuple(c.get("Value") for c in frame.get("Choices", []) if isinstance(c, dict))
        return (frame.get("BackgroundRow"), digest, values, bool(frame.get("Ended")))

    rows = subprocess.run([str(build / "nexas_tools"), "scenes", str(game)],
                          capture_output=True, text=True, timeout=300).stdout.splitlines()
    found = None
    with tempfile.TemporaryDirectory() as saves:
        engine = ct.c_void_p(lib.nexas_engine_create())
        try:
            def ecall(op, **kw):
                raw = lib.nexas_engine_call(engine, json.dumps(dict(Op=op, **kw)).encode())
                return json.loads(raw) if raw else {}

            def engine_outcome(value):
                ecall("Resume", Value=value)
                for _ in range(5000):
                    kind = ecall("Run").get("Kind")
                    if kind in (2, 3):
                        return stable(ecall("Frame"))
                    if kind == 4:
                        buttons = ecall("Frame").get("Buttons") or [0]
                        ecall("Resume", Value=buttons[0])
                    else:
                        ecall("Resume")
                return None

            if not ecall("Open", GameDir=str(game), SaveDir=saves).get("Ok"):
                raise SystemExit("open failed")
            for row in rows:
                fields = row.split("\t")
                if len(fields) < 2:
                    continue
                if not ecall("Start", File=fields[0], Function=int(fields[1])).get("Ok"):
                    continue
                slots = None
                dirty = False
                for _ in range(3000):
                    kind = ecall("Run").get("Kind")
                    if kind == 2:
                        values = [c["Value"] for c in ecall("Frame").get("Choices", [])]
                        if len(values) >= 2 and not dirty:
                            slots = values
                        break
                    if kind == 3:
                        break
                    if kind == 4:
                        dirty = True
                        buttons = ecall("Frame").get("Buttons") or [0]
                        ecall("Resume", Value=buttons[0])
                    else:
                        ecall("Resume")
                if not slots or not ecall("Save", Slot=1, AtChoice=True).get("Ok"):
                    continue
                outcomes = []
                for value in slots:
                    if not ecall("Load", Slot=1).get("Ok"):
                        outcomes = None
                        break
                    outcomes.append(engine_outcome(value))
                if outcomes and None not in outcomes and len(set(outcomes)) == len(outcomes):
                    found = (fields[0], int(fields[1]), slots, outcomes)
                    break
        finally:
            lib.nexas_engine_destroy(engine)
    if not found:
        raise SystemExit("no usable choice entry found")
    file_name, function, slots, outcomes = found
    count = len(slots)
    print(f"slots={count}")

    def trial(names):
        with tempfile.TemporaryDirectory() as saves:
            handle = ct.c_void_p(lib.nexas_game_create())
            try:
                def gcall(op, **kw):
                    raw = lib.nexas_game_call(handle, json.dumps(dict(Op=op, **kw)).encode())
                    return json.loads(raw) if raw else {}

                def gframe():
                    return gcall("Frame", Skipping=False, BgmPlaying=True)

                def key(name, down):
                    lib.nexas_game_key(handle, name.encode(), 1 if down else 0)

                def step(frames=1):
                    for _ in range(frames):
                        lib.nexas_game_step(handle, 16)

                def tap(name):
                    key(name, True)
                    step(3)
                    key(name, False)
                    step(3)

                rc = lib.nexas_game_open(handle, str(game).encode(), saves.encode(),
                                          str(Path(saves) / "settings.json").encode())
                if int(rc) != 0:
                    return -99
                if not gcall("StartScript", File=file_name, Function=function).get("Ok"):
                    return -99
                reached = False
                for _ in range(8000):
                    step(2)
                    frame = gframe()
                    values = [c.get("Value") for c in frame.get("Choices", []) if isinstance(c, dict)]
                    if values == slots:
                        step(150)
                        reached = True
                        break
                    if frame.get("Ended"):
                        break
                    tap("Return")
                if not reached:
                    return -99
                for name in names:
                    tap(name)
                tap("Return")
                for _ in range(4000):
                    step(2)
                    frame = gframe()
                    if frame.get("Choices") or frame.get("Ended"):
                        result = stable(frame)
                        return outcomes.index(result) if result in outcomes else -2
                    tap("Return")
                return -3
            finally:
                lib.nexas_game_destroy(handle)

    failures = 0
    baseline = trial([])
    print(f"baseline={baseline}")
    if not 0 <= baseline < count:
        failures += 1
    else:
        checks = [
            ("down_edge", ["Down"] * (count - 1 - baseline) + ["Down"], 0),
            ("up_edge", ["Up"] * baseline + ["Up"], count - 1),
            ("first_then_down", ["Up"] * baseline + ["Down"], 1),
            ("last_then_up", ["Down"] * (count - 1 - baseline) + ["Up"], count - 2),
        ]
        for label, names, expected in checks:
            got = trial(names)
            print(f"{label}={got} expected={expected}")
            if got != expected:
                failures += 1
    print(f"failures={failures}")
    if failures:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
